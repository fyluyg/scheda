//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_framework.hpp
/// \brief       Lightweight host unit-test framework (no dependencies).
///              Each test translation unit keeps its own counters via
///              internal linkage; suite_summary prints the local stats.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_TESTS_TEST_FRAMEWORK_HPP_
#define SCHEDA_TESTS_TEST_FRAMEWORK_HPP_

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/types.hpp"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond)                                                        \
    do                                                                     \
    {                                                                      \
        g_checks++;                                                        \
        if (!(cond))                                                       \
        {                                                                  \
            g_fails++;                                                     \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                  \
    } while (0)

#define CHECK_EQ(actual, expected)                                         \
    do                                                                     \
    {                                                                      \
        long long a_ = (long long)(actual);                                \
        long long e_ = (long long)(expected);                              \
        g_checks++;                                                        \
        if (a_ != e_)                                                      \
        {                                                                  \
            g_fails++;                                                     \
            printf("  FAIL %s:%d  %s == %lld, expected %lld\n",            \
                   __FILE__, __LINE__, #actual, a_, e_);                   \
        }                                                                  \
    } while (0)

#define CHECK_STR(actual, expected)                                        \
    do                                                                     \
    {                                                                      \
        const std::string a_ = (actual);                                   \
        const std::string e_ = (expected);                                 \
        g_checks++;                                                        \
        if (a_ != e_)                                                      \
        {                                                                  \
            g_fails++;                                                     \
            printf("  FAIL %s:%d  %s == \"%s\", expected \"%s\"\n",        \
                   __FILE__, __LINE__, #actual, a_.c_str(), e_.c_str());   \
        }                                                                  \
    } while (0)

#define CHECK_NEAR(actual, expected, eps)                                  \
    do                                                                     \
    {                                                                      \
        double a_ = (double)(actual);                                      \
        double e_ = (double)(expected);                                    \
        double d_ = a_ > e_ ? a_ - e_ : e_ - a_;                           \
        g_checks++;                                                        \
        if (d_ > (eps))                                                    \
        {                                                                  \
            g_fails++;                                                     \
            printf("  FAIL %s:%d  %s == %g, expected %g +/- %g\n",         \
                   __FILE__, __LINE__, #actual, a_, e_, (double)(eps));    \
        }                                                                  \
    } while (0)

static int suite_summary(const char *name)
{
    const int checks = g_checks;
    const int fails = g_fails;
    g_checks = 0;
    g_fails = 0;
    printf("%s: %d checks, %d failed\n", name, checks, fails);
    return fails;
}

/* ── Small shared helpers (used by most backend tests) ───────────── */

/// True when `haystack` contains `needle`.
inline bool has(const scheda::string &haystack, const char *needle)
{
    return haystack.find(needle) != scheda::string::npos;
}

/// Number of (possibly overlapping) occurrences of `needle`.
inline int count_occurrences(const scheda::string &haystack,
                             const char *needle)
{
    int n = 0;
    std::size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != scheda::string::npos)
    {
        ++n;
        pos += std::strlen(needle);
    }
    return n;
}

#endif /* SCHEDA_TESTS_TEST_FRAMEWORK_HPP_ */
