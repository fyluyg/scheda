//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr_builtins.cpp
/// \brief       Built-in function library of the expression evaluator.
///
///              Math, string, date/time and logic helpers callable from
///              report scripts. Built-ins are resolved before user
///              functions, so a script cannot silently shadow e.g.
///              round(); defining a function with a built-in name
///              reports an error instead. Split out of expr.cpp.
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
/// 2026-12-18 | 0.1.1 | fylu | localtime_s/localtime_r folded into
///              common/plat/plat_util.hpp (plat::local_time)
//********************************************************************
#include "core/expr_internal.hpp"

#include "plat/plat_util.hpp"

#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <random>
#include <utility>
#include <vector>

namespace scheda {

using namespace expr_detail;

namespace {

/// Script expressions may call a small standard library: math,
/// string, date/time and logic helpers (see expr_builtins.cpp).
// ── Date/time helpers ───────────────────────────────────────────
//
// Date values use `YYYY-MM-DD` / `YYYY-MM-DD HH:MM:SS` strings (the
// same shape as $V{date}/$V{time}); an all-numeric string is read as
// Unix epoch seconds.

void local_tm(std::time_t t, std::tm &out)
{
    scheda::plat::local_time(t, out);
}

bool parse_date(const string &s, std::tm &t)
{
    std::memset(&t, 0, sizeof(t));
    if (s.empty())
        return false;
    // Epoch seconds.
    char *end = nullptr;
    const double epoch = std::strtod(s.c_str(), &end);
    if (end != s.c_str() && *end == '\0')
    {
        const std::time_t secs = static_cast<std::time_t>(epoch);
        local_tm(secs, t);
        return true;
    }
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
    const int got = std::sscanf(s.c_str(), "%d-%d-%d %d:%d:%d",
                                &y, &mo, &d, &h, &mi, &se);
    if (got < 3 || y < 1900 || mo < 1 || mo > 12 || d < 1 || d > 31)
        return false;
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = got >= 6 ? h : 0;
    t.tm_min = got >= 5 ? mi : 0;
    t.tm_sec = got >= 4 ? se : 0;
    std::mktime(&t); // normalise (fills tm_wday/tm_yday)
    return true;
}

/// Format a date with a pattern: yyyy/yy year, MM month, dd day,
/// HH hour, mm minute, ss second; every other character is literal
/// (`yyyy-MM-dd`, `yyyy年MM月dd日`). A single token character drops
/// the zero padding (M -> 1, d -> 5).
string fmt_date_pattern(const std::tm &t, const string &pattern)
{
    string out;
    out.reserve(pattern.size() + 8);
    for (std::size_t i = 0; i < pattern.size();)
    {
        const char c = pattern[i];
        const bool token = c == 'y' || c == 'M' || c == 'd' ||
                           c == 'H' || c == 'm' || c == 's';
        if (!token)
        {
            out.push_back(c);
            ++i;
            continue;
        }
        std::size_t run = 1;
        while (i + run < pattern.size() && pattern[i + run] == c)
            ++run;
        char buf[16];
        if (c == 'y')
            std::snprintf(buf, sizeof(buf), run >= 3 ? "%04d" : "%02d",
                          run >= 3 ? t.tm_year + 1900
                                   : (t.tm_year + 1900) % 100);
        else if (c == 'M')
            std::snprintf(buf, sizeof(buf), run >= 2 ? "%02d" : "%d",
                          t.tm_mon + 1);
        else if (c == 'd')
            std::snprintf(buf, sizeof(buf), run >= 2 ? "%02d" : "%d",
                          t.tm_mday);
        else if (c == 'H')
            std::snprintf(buf, sizeof(buf), run >= 2 ? "%02d" : "%d",
                          t.tm_hour);
        else if (c == 'm')
            std::snprintf(buf, sizeof(buf), run >= 2 ? "%02d" : "%d",
                          t.tm_min);
        else
            std::snprintf(buf, sizeof(buf), run >= 2 ? "%02d" : "%d",
                          t.tm_sec);
        out += buf;
        i += run;
    }
    return out;
}

string fmt_date_time(const std::tm &t, bool with_time)
{
    char buf[32];
    std::strftime(buf, sizeof(buf),
                  with_time ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d", &t);
    return string(buf);
}

/// True when the string carries a time-of-day part (after a space).
bool has_time_part(const string &s)
{
    const std::size_t sp = s.find(' ');
    if (sp == string::npos)
        return false;
    return s.find(':', sp) != string::npos;
}

// ── Math built-ins ──────────────────────────────────────────────

value bn_abs(const std::vector<value> &args, string &)
{
    return v_num(std::fabs(arg_num(args, 0)));
}

value bn_round(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    if (args.size() < 2)
        return v_num(std::round(x));
    const double p = std::pow(10.0, arg_num(args, 1));
    return v_num(std::round(x * p) / p);
}

value bn_floor(const std::vector<value> &args, string &)
{
    return v_num(std::floor(arg_num(args, 0)));
}

value bn_ceil(const std::vector<value> &args, string &)
{
    return v_num(std::ceil(arg_num(args, 0)));
}

value bn_trunc(const std::vector<value> &args, string &)
{
    return v_num(std::trunc(arg_num(args, 0)));
}

value bn_sqrt(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(x < 0.0 ? 0.0 : std::sqrt(x));
}

value bn_pow(const std::vector<value> &args, string &)
{
    return v_num(std::pow(arg_num(args, 0), arg_num(args, 1)));
}

value bn_exp(const std::vector<value> &args, string &)
{
    return v_num(std::exp(arg_num(args, 0)));
}

value bn_log(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(x <= 0.0 ? 0.0 : std::log(x));
}

value bn_log10(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(x <= 0.0 ? 0.0 : std::log10(x));
}

value bn_mod(const std::vector<value> &args, string &)
{
    const double b = arg_num(args, 1);
    return v_num(b == 0.0 ? 0.0 : std::fmod(arg_num(args, 0), b));
}

value bn_min(const std::vector<value> &args, string &)
{
    double m = arg_num(args, 0);
    for (std::size_t i = 1; i < args.size(); ++i)
        m = std::min(m, arg_num(args, i));
    return v_num(m);
}

value bn_max(const std::vector<value> &args, string &)
{
    double m = arg_num(args, 0);
    for (std::size_t i = 1; i < args.size(); ++i)
        m = std::max(m, arg_num(args, i));
    return v_num(m);
}

value bn_sign(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0));
}

value bn_clamp(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(std::max(arg_num(args, 1),
                          std::min(arg_num(args, 2), x)));
}

value bn_pi(const std::vector<value> &, string &)
{
    return v_num(3.141592653589793);
}

value bn_random(const std::vector<value> &args, string &)
{
    // Local engine instead of std::srand/std::rand: a process-global
    // seed would leak between reports and race across concurrent
    // renders (the C ABI is thread-safe per engine instance).
    std::uint32_t seed;
    if (!args.empty())
        seed = static_cast<std::uint32_t>(arg_int(args, 0));
    else
        seed = std::random_device{}();
    std::mt19937 gen(seed);
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    return v_num(dist(gen));
}

// ── String built-ins ────────────────────────────────────────────
//
// All functions work on bytes; non-ASCII UTF-8 is passed through
// untouched (case mapping and whitespace trimming apply to ASCII
// only, which is safe for UTF-8 payloads).

value bn_len(const std::vector<value> &args, string &)
{
    return v_num(static_cast<double>(arg_str(args, 0).size()));
}

value bn_upper(const std::vector<value> &args, string &)
{
    return v_str(str_upper(arg_str(args, 0)));
}

value bn_lower(const std::vector<value> &args, string &)
{
    return v_str(str_lower(arg_str(args, 0)));
}

value bn_trim(const std::vector<value> &args, string &)
{
    return v_str(str_trim(arg_str(args, 0), true, true));
}

value bn_ltrim(const std::vector<value> &args, string &)
{
    return v_str(str_trim(arg_str(args, 0), true, false));
}

value bn_rtrim(const std::vector<value> &args, string &)
{
    return v_str(str_trim(arg_str(args, 0), false, true));
}

value bn_substr(const std::vector<value> &args, string &err)
{
    const string s = arg_str(args, 0);
    // 1-based start (reporting convention, like FastReport Copy()).
    const long start = arg_int(args, 1);
    long len = args.size() > 2 ? arg_int(args, 2) : -1;
    if (start < 1 || len < -1)
    {
        err = "substr: start must be >= 1";
        return v_str(string());
    }
    const std::size_t b = static_cast<std::size_t>(start - 1);
    if (b >= s.size())
        return v_str(string());
    const std::size_t n = len < 0 ? string::npos
                                  : static_cast<std::size_t>(len);
    return v_str(s.substr(b, n));
}

value bn_replace(const std::vector<value> &args, string &)
{
    string s = arg_str(args, 0);
    const string old = arg_str(args, 1);
    const string repl = arg_str(args, 2);
    if (old.empty())
        return v_str(std::move(s));
    for (std::size_t at = s.find(old); at != string::npos;
         at = s.find(old, at + repl.size()))
        s.replace(at, old.size(), repl);
    return v_str(std::move(s));
}

value bn_repeat(const std::vector<value> &args, string &err)
{
    const string s = arg_str(args, 0);
    const long n = std::max(0L, arg_int(args, 1));
    // Data-driven size cap: a template referencing a hostile value
    // must not be able to allocate unbounded memory here.
    constexpr long k_max_repeat = 1000000; // 1M chars
    if (!s.empty() &&
        n > k_max_repeat / static_cast<long>(s.size()))
    {
        err = "repeat: result too large";
        return v_str(string());
    }
    string out;
    out.reserve(s.size() * static_cast<std::size_t>(n));
    for (long i = 0; i < n; ++i)
        out += s;
    return v_str(std::move(out));
}

value bn_concat(const std::vector<value> &args, string &)
{
    string out;
    for (const value &v : args)
        out += value_to_string(v);
    return v_str(std::move(out));
}

value bn_pad(const std::vector<value> &args, string &err, bool left)
{
    string s = arg_str(args, 0);
    const long width = arg_int(args, 1);
    if (width < 0)
    {
        err = left ? "padLeft: width must be >= 0"
                   : "padRight: width must be >= 0";
        return v_str(string());
    }
    if (static_cast<long>(s.size()) >= width)
        return v_str(std::move(s));
    string pad = args.size() > 2 ? arg_str(args, 2) : string(" ");
    if (pad.empty())
        pad = " ";
    const std::size_t need =
        static_cast<std::size_t>(width) - s.size();
    constexpr std::size_t k_max_pad = 1000000; // 1M chars
    if (need > k_max_pad)
    {
        err = left ? "padLeft: result too large"
                   : "padRight: result too large";
        return v_str(string());
    }
    string fill;
    fill.reserve(need);
    while (fill.size() < need)
        fill += pad;
    fill.resize(need);
    return v_str(left ? fill + s : s + fill);
}

value bn_pad_left(const std::vector<value> &args, string &err)
{
    return bn_pad(args, err, true);
}

value bn_pad_right(const std::vector<value> &args, string &err)
{
    return bn_pad(args, err, false);
}

value bn_contains(const std::vector<value> &args, string &)
{
    const string s = arg_str(args, 0);
    return v_num(s.find(arg_str(args, 1)) != string::npos ? 1.0 : 0.0);
}

value bn_starts_with(const std::vector<value> &args, string &)
{
    const string s = arg_str(args, 0);
    const string pre = arg_str(args, 1);
    return v_num(s.size() >= pre.size() &&
                         s.compare(0, pre.size(), pre) == 0
                     ? 1.0 : 0.0);
}

value bn_ends_with(const std::vector<value> &args, string &)
{
    const string s = arg_str(args, 0);
    const string suf = arg_str(args, 1);
    return v_num(s.size() >= suf.size() &&
                         s.compare(s.size() - suf.size(), suf.size(),
                                   suf) == 0
                     ? 1.0 : 0.0);
}

value bn_index_of(const std::vector<value> &args, string &)
{
    const string s = arg_str(args, 0);
    const std::size_t at = s.find(arg_str(args, 1));
    return v_num(at == string::npos ? 0.0 :
                  static_cast<double>(at + 1));
}

value bn_last_index_of(const std::vector<value> &args, string &)
{
    const string s = arg_str(args, 0);
    const std::size_t at = s.rfind(arg_str(args, 1));
    return v_num(at == string::npos ? 0.0 :
                  static_cast<double>(at + 1));
}

value bn_split(const std::vector<value> &args, string &err)
{
    const string s = arg_str(args, 0);
    const string sep = arg_str(args, 1);
    const long idx = arg_int(args, 2); // 1-based
    if (idx < 1)
    {
        err = "split: index must be >= 1";
        return v_str(string());
    }
    long seen = 0;
    std::size_t b = 0;
    for (;;)
    {
        const std::size_t at = s.find(sep, b);
        if (++seen == idx)
            return v_str(at == string::npos
                             ? s.substr(b)
                             : s.substr(b, at - b));
        if (at == string::npos)
            return v_str(string());
        b = at + sep.size();
    }
}

value bn_to_number(const std::vector<value> &args, string &)
{
    return v_num(as_number(args[0]));
}

value bn_to_string(const std::vector<value> &args, string &)
{
    return v_str(value_to_string(args[0]));
}

value bn_format_number(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    const int decimals = std::max(0, std::min(12, static_cast<int>(
                                          arg_int(args, 1))));
    // std::round (half away from zero) instead of printf's banker's
    // rounding, so -1234.5 formats as -1,235 like a report user expects.
    const double scale = std::pow(10.0, decimals);
    const double rounded = std::round(x * scale) / scale;
    char fmt[16];
    std::snprintf(fmt, sizeof(fmt), "%%.%df", decimals);
    char buf[80];
    const int n = std::snprintf(buf, sizeof(buf), fmt, rounded);
    string s;
    if (n < 0 || n >= static_cast<int>(sizeof(buf)))
    {
        // Huge integer magnitudes overflow the fixed buffer: widen
        // it instead of silently truncating the number.
        std::vector<char> big(n > 0 ? static_cast<std::size_t>(n) + 1
                                    : 512);
        std::snprintf(big.data(), big.size(), fmt, rounded);
        s.assign(big.data());
    }
    else
        s.assign(buf);
    const std::size_t dot = s.find('.');
    const std::size_t int_part = dot == string::npos ? s.size() : dot;
    const string dec = dot == string::npos ? string() : s.substr(dot);
    std::size_t start = 0;
    string sign;
    if (int_part > 0 && (s[0] == '-' || s[0] == '+'))
    {
        if (s[0] == '-')
            sign = "-";
        start = 1;
    }
    const std::size_t digits = int_part - start;
    if (digits == 0)
        return v_str("0" + dec);
    string grouped = sign;
    grouped.reserve(int_part + digits / 3 + 1);
    const std::size_t first = digits % 3 == 0 ? 3 : digits % 3;
    grouped.append(s, start, first);
    for (std::size_t i = start + first; i < int_part; i += 3)
    {
        grouped.push_back(',');
        grouped.append(s, i, 3);
    }
    return v_str(grouped + dec);
}

// ── Date/time built-ins ───────────────────────────────────────

value bn_now(const std::vector<value> &, string &)
{
    const std::time_t t = std::time(nullptr);
    std::tm tmv;
    local_tm(t, tmv);
    return v_str(fmt_date_time(tmv, true));
}

value bn_today(const std::vector<value> &, string &)
{
    const std::time_t t = std::time(nullptr);
    std::tm tmv;
    local_tm(t, tmv);
    return v_str(fmt_date_time(tmv, false));
}

value bn_date(const std::vector<value> &args, string &err)
{
    if (args.empty())
        return bn_today(args, err);
    std::tm tmv;
    if (!parse_date(arg_str(args, 0), tmv))
    {
        err = "date: cannot parse \"" + arg_str(args, 0) + "\"";
        return v_str(string());
    }
    return v_str(fmt_date_time(tmv, false));
}

value bn_time(const std::vector<value> &args, string &err)
{
    if (args.empty())
    {
        const std::time_t t = std::time(nullptr);
        std::tm tmv;
        local_tm(t, tmv);
        char buf[16];
        std::strftime(buf, sizeof(buf), "%H:%M:%S", &tmv);
        return v_str(string(buf));
    }
    std::tm tmv;
    if (!parse_date(arg_str(args, 0), tmv))
    {
        err = "time: cannot parse \"" + arg_str(args, 0) + "\"";
        return v_str(string());
    }
    char buf[16];
    std::strftime(buf, sizeof(buf), "%H:%M:%S", &tmv);
    return v_str(string(buf));
}

value date_part(const std::vector<value> &args, string &err,
                std::tm &tmv)
{
    if (args.empty())
    {
        const std::time_t t = std::time(nullptr);
        local_tm(t, tmv);
        return v_str(string());
    }
    if (!parse_date(arg_str(args, 0), tmv))
    {
        err = "cannot parse date \"" + arg_str(args, 0) + "\"";
        return v_str(string());
    }
    return v_str(string());
}

value bn_year(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_year + 1900) : v_str(string());
}

value bn_month(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_mon + 1) : v_str(string());
}

value bn_day(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_mday) : v_str(string());
}

value bn_hour(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_hour) : v_str(string());
}

value bn_minute(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_min) : v_str(string());
}

value bn_second(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_sec) : v_str(string());
}

value bn_weekday(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    // Monday = 1 .. Sunday = 7.
    return err.empty() ? v_num((tmv.tm_wday + 6) % 7 + 1)
                       : v_str(string());
}

value bn_week_num(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    if (!err.empty())
        return v_str(string());
    // ISO week approximation: Thursday of the current week decides.
    const int mon0 = (tmv.tm_wday + 6) % 7; // 0 = Monday
    const int thursday = tmv.tm_yday - mon0 + 3;
    return v_num((thursday + 7) / 7);
}

value bn_day_of_year(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_yday + 1) : v_str(string());
}

value bn_quarter(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    return err.empty() ? v_num(tmv.tm_mon / 3 + 1) : v_str(string());
}

bool is_leap_year(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

value bn_days_in_month(const std::vector<value> &args, string &err)
{
    const int y = static_cast<int>(arg_int(args, 0));
    const int m = static_cast<int>(arg_int(args, 1));
    if (y < 1900 || m < 1 || m > 12)
    {
        err = "daysInMonth: month must be 1..12";
        return v_str(string());
    }
    static const int days[] = {31, 28, 31, 30, 31, 30,
                               31, 31, 30, 31, 30, 31};
    int d = days[m - 1];
    if (m == 2 && is_leap_year(y))
        d = 29;
    return v_num(d);
}

value bn_is_leap_year(const std::vector<value> &args, string &)
{
    return v_num(is_leap_year(static_cast<int>(arg_int(args, 0)))
                     ? 1.0 : 0.0);
}

value bn_day_name(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    if (!err.empty())
        return v_str(string());
    const bool zh = args.size() > 1 && arg_str(args, 1) == "zh";
    static const char *en[] = {"Sunday",   "Monday", "Tuesday",
                               "Wednesday", "Thursday", "Friday",
                               "Saturday"};
    static const char *cn[] = {"星期日", "星期一", "星期二", "星期三",
                               "星期四", "星期五", "星期六"};
    return v_str(string(zh ? cn[tmv.tm_wday] : en[tmv.tm_wday]));
}

value bn_month_name(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    date_part(args, err, tmv);
    if (!err.empty())
        return v_str(string());
    const bool zh = args.size() > 1 && arg_str(args, 1) == "zh";
    static const char *en[] = {"January", "February", "March", "April",
                               "May", "June", "July", "August",
                               "September", "October", "November",
                               "December"};
    static const char *cn[] = {"一月", "二月", "三月", "四月", "五月",
                               "六月", "七月", "八月", "九月", "十月",
                               "十一月", "十二月"};
    return v_str(string(zh ? cn[tmv.tm_mon] : en[tmv.tm_mon]));
}

value bn_date_add(const std::vector<value> &args, string &err)
{
    const string in = arg_str(args, 0);
    std::tm tmv;
    if (!parse_date(in, tmv))
    {
        err = "dateAdd: cannot parse date \"" + in + "\"";
        return v_str(string());
    }
    const long n = arg_int(args, 1);
    const string unit = arg_str(args, 2);
    if (unit == "year")
        tmv.tm_year += static_cast<int>(n);
    else if (unit == "month")
        tmv.tm_mon += static_cast<int>(n);
    else if (unit == "day")
        tmv.tm_mday += static_cast<int>(n);
    else if (unit == "hour")
        tmv.tm_hour += static_cast<int>(n);
    else if (unit == "minute")
        tmv.tm_min += static_cast<int>(n);
    else if (unit == "second")
        tmv.tm_sec += static_cast<int>(n);
    else
    {
        err = "dateAdd: unknown unit \"" + unit + "\"";
        return v_str(string());
    }
    std::mktime(&tmv); // normalise overflows (e.g. 2026-01-31 + 1 month)
    return v_str(fmt_date_time(tmv, has_time_part(in)));
}

value bn_date_diff(const std::vector<value> &args, string &err)
{
    std::tm a{};
    std::tm b{};
    if (!parse_date(arg_str(args, 0), a) ||
        !parse_date(arg_str(args, 1), b))
    {
        err = "dateDiff: cannot parse date";
        return v_str(string());
    }
    const string unit = arg_str(args, 2);
    if (unit == "year")
        return v_num((b.tm_year + 1900) - (a.tm_year + 1900));
    if (unit == "month")
        return v_num(((b.tm_year + 1900) - (a.tm_year + 1900)) * 12 +
                     (b.tm_mon - a.tm_mon));
    const double diff = std::difftime(std::mktime(&b), std::mktime(&a));
    if (unit == "day")
        return v_num(diff / 86400.0);
    if (unit == "hour")
        return v_num(diff / 3600.0);
    if (unit == "minute")
        return v_num(diff / 60.0);
    if (unit == "second")
        return v_num(diff);
    err = "dateDiff: unknown unit \"" + unit + "\"";
    return v_str(string());
}

value bn_format_date(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    if (!parse_date(arg_str(args, 0), tmv))
    {
        err = "formatDate: cannot parse date";
        return v_str(string());
    }
    return v_str(fmt_date_pattern(tmv, arg_str(args, 1)));
}

value bn_parse_date(const std::vector<value> &args, string &err)
{
    std::tm tmv;
    if (!parse_date(arg_str(args, 0), tmv))
    {
        err = "parseDate: cannot parse \"" + arg_str(args, 0) + "\"";
        return v_str(string());
    }
    return v_num(static_cast<double>(std::mktime(&tmv)));
}

value bn_age(const std::vector<value> &args, string &err)
{
    std::tm birth;
    if (!parse_date(arg_str(args, 0), birth))
    {
        err = "age: cannot parse birth date";
        return v_str(string());
    }
    std::tm ref;
    if (args.size() > 1)
    {
        if (!parse_date(arg_str(args, 1), ref))
        {
            err = "age: cannot parse reference date";
            return v_str(string());
        }
    }
    else
    {
        const std::time_t t = std::time(nullptr);
        local_tm(t, ref);
    }
    long years = (ref.tm_year + 1900) - (birth.tm_year + 1900);
    if (ref.tm_mon < birth.tm_mon ||
        (ref.tm_mon == birth.tm_mon && ref.tm_mday < birth.tm_mday))
        --years;
    return v_num(static_cast<double>(std::max(0L, years)));
}

// ── Logic / misc built-ins ──────────────────────────────────────

value bn_iif(const std::vector<value> &args, string &)
{
    // All three arguments are evaluated before the call (no short
    // circuit) — use if() for lazy branches.
    return truthy(args[0]) ? args[1] : args[2];
}

value bn_is_null(const std::vector<value> &args, string &)
{
    return v_num(value_to_string(args[0]).empty() ? 1.0 : 0.0);
}

value bn_nvl(const std::vector<value> &args, string &)
{
    return value_to_string(args[0]).empty() ? args[1] : args[0];
}

value bn_coalesce(const std::vector<value> &args, string &)
{
    for (const value &v : args)
        if (!value_to_string(v).empty())
            return v;
    return v_str(string());
}

value bn_choose(const std::vector<value> &args, string &)
{
    const long idx = arg_int(args, 0); // 1-based
    if (idx < 1 || static_cast<std::size_t>(idx) >= args.size())
        return v_str(string());
    return args[static_cast<std::size_t>(idx)];
}

value bn_between(const std::vector<value> &args, string &)
{
    const double x = arg_num(args, 0);
    return v_num(x >= arg_num(args, 1) && x <= arg_num(args, 2)
                     ? 1.0 : 0.0);
}

value bn_in_list(const std::vector<value> &args, string &)
{
    const string x = value_to_string(args[0]);
    for (std::size_t i = 1; i < args.size(); ++i)
        if (x == value_to_string(args[i]))
            return v_num(1.0);
    return v_num(0.0);
}

value bn_isnum(const std::vector<value> &args, string &)
{
    const value &v = args[0];
    if (v.k == value::kind::number)
        return v_num(1.0);
    double d = 0.0;
    return v_num(parseable_number(v, d) ? 1.0 : 0.0);
}

value bn_isblank(const std::vector<value> &args, string &)
{
    const string s = value_to_string(args[0]);
    for (const char c : s)
        if (!std::isspace(static_cast<unsigned char>(c)))
            return v_num(0.0);
    return v_num(1.0);
}

// ── Built-in registry ───────────────────────────────────────────

inline static const builtin k_builtins[] = {
    {"abs", 1, 1, bn_abs},
    {"age", 1, 2, bn_age},
    {"between", 3, 3, bn_between},
    {"ceil", 1, 1, bn_ceil},
    {"choose", 2, -1, bn_choose},
    {"clamp", 3, 3, bn_clamp},
    {"coalesce", 1, -1, bn_coalesce},
    {"concat", 1, -1, bn_concat},
    {"contains", 2, 2, bn_contains},
    {"date", 0, 1, bn_date},
    {"dateAdd", 3, 3, bn_date_add},
    {"dateDiff", 3, 3, bn_date_diff},
    {"day", 0, 1, bn_day},
    {"dayName", 1, 2, bn_day_name},
    {"dayOfYear", 0, 1, bn_day_of_year},
    {"daysInMonth", 2, 2, bn_days_in_month},
    {"endsWith", 2, 2, bn_ends_with},
    {"exp", 1, 1, bn_exp},
    {"floor", 1, 1, bn_floor},
    {"formatDate", 2, 2, bn_format_date},
    {"formatNumber", 1, 2, bn_format_number},
    {"hour", 0, 1, bn_hour},
    {"iif", 3, 3, bn_iif},
    {"indexOf", 2, 2, bn_index_of},
    {"inList", 2, -1, bn_in_list},
    {"isLeapYear", 1, 1, bn_is_leap_year},
    {"isNull", 1, 1, bn_is_null},
    {"isblank", 1, 1, bn_isblank},
    {"isnum", 1, 1, bn_isnum},
    {"lastIndexOf", 2, 2, bn_last_index_of},
    {"len", 1, 1, bn_len},
    {"log", 1, 1, bn_log},
    {"log10", 1, 1, bn_log10},
    {"lower", 1, 1, bn_lower},
    {"ltrim", 1, 1, bn_ltrim},
    {"max", 1, -1, bn_max},
    {"min", 1, -1, bn_min},
    {"minute", 0, 1, bn_minute},
    {"mod", 2, 2, bn_mod},
    {"month", 0, 1, bn_month},
    {"monthName", 1, 2, bn_month_name},
    {"now", 0, 0, bn_now},
    {"nvl", 2, 2, bn_nvl},
    {"padLeft", 2, 3, bn_pad_left},
    {"padRight", 2, 3, bn_pad_right},
    {"parseDate", 1, 1, bn_parse_date},
    {"pi", 0, 0, bn_pi},
    {"pow", 2, 2, bn_pow},
    {"quarter", 0, 1, bn_quarter},
    {"random", 0, 1, bn_random},
    {"repeat", 2, 2, bn_repeat},
    {"replace", 3, 3, bn_replace},
    {"round", 1, 2, bn_round},
    {"rtrim", 1, 1, bn_rtrim},
    {"second", 0, 1, bn_second},
    {"sign", 1, 1, bn_sign},
    {"split", 3, 3, bn_split},
    {"sqrt", 1, 1, bn_sqrt},
    {"startsWith", 2, 2, bn_starts_with},
    {"substr", 2, 3, bn_substr},
    {"time", 0, 1, bn_time},
    {"toNumber", 1, 1, bn_to_number},
    {"today", 0, 0, bn_today},
    {"toString", 1, 1, bn_to_string},
    {"trim", 1, 1, bn_trim},
    {"trunc", 1, 1, bn_trunc},
    {"upper", 1, 1, bn_upper},
    {"weekNum", 0, 1, bn_week_num},
    {"weekday", 0, 1, bn_weekday},
    {"year", 0, 1, bn_year},
};

} // namespace

namespace expr_detail {

value v_num(double d)
{
    return {value::kind::number, d, string()};
}

value v_str(string s)
{
    return {value::kind::string, 0.0, std::move(s)};
}

string arg_str(const std::vector<value> &args, std::size_t i)
{
    return i < args.size() ? value_to_string(args[i]) : string();
}

double arg_num(const std::vector<value> &args, std::size_t i)
{
    return i < args.size() ? as_number(args[i]) : 0.0;
}

long arg_int(const std::vector<value> &args, std::size_t i)
{
    if (i >= args.size())
        return 0L;
    // double → long is UB for NaN/Inf/out-of-range values (reachable
    // through pow(-1, 0.5), 1e999 literals, ...): clamp first.
    const double d = as_number(args[i]);
    if (std::isnan(d))
        return 0L;
    if (d >= 9.0e18)
        return LONG_MAX;
    if (d <= -9.0e18)
        return LONG_MIN;
    return static_cast<long>(d);
}

string str_upper(const string &s)
{
    string out(s);
    for (char &c : out)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return out;
}

string str_lower(const string &s)
{
    string out(s);
    for (char &c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

string str_trim(const string &s, bool left, bool right)
{
    std::size_t b = 0;
    std::size_t e = s.size();
    if (left)
        while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
            ++b;
    if (right)
        while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
            --e;
    return s.substr(b, e - b);
}

const builtin *builtin_lookup(const string &name)
{
    for (const builtin &b : k_builtins)
        if (name == b.name)
            return &b;
    return nullptr;
}

} // namespace expr_detail

} // namespace scheda
