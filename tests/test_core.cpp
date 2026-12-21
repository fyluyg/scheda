//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_core.cpp
/// \brief       Core layer unit tests (reflection + colour).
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
#include "test_framework.hpp"

#include "core/expr.hpp"
#include "core/reflection.hpp"

namespace {

struct sample
{
    scheda::string name;
    scheda::color fill;
    std::int64_t count = 0;
    double ratio = 0.0;
    bool enabled = false;
};

const scheda::prop_table &sample_props()
{
    static const scheda::prop_table t = {
        scheda::make_prop("name", scheda::prop_kind::str, &sample::name),
        scheda::make_prop("fill", scheda::prop_kind::color, &sample::fill),
        scheda::make_prop("count", scheda::prop_kind::i64, &sample::count),
        scheda::make_prop("ratio", scheda::prop_kind::f64, &sample::ratio),
        scheda::make_prop("enabled", scheda::prop_kind::boolean,
                          &sample::enabled),
    };
    return t;
}

int test_reflection()
{
    sample s;
    CHECK(scheda::prop_set(&s, sample_props(), "name", "hello"));
    CHECK(scheda::prop_set(&s, sample_props(), "fill", "#102030"));
    CHECK(scheda::prop_set(&s, sample_props(), "count", "42"));
    CHECK(scheda::prop_set(&s, sample_props(), "ratio", "1.5"));
    CHECK(scheda::prop_set(&s, sample_props(), "enabled", "true"));

    CHECK_STR(s.name, "hello");
    CHECK_EQ(s.count, 42);
    CHECK_NEAR(s.ratio, 1.5, 1e-9);
    CHECK(s.enabled);
    CHECK_EQ(s.fill.r, 0x10);
    CHECK_EQ(s.fill.g, 0x20);
    CHECK_EQ(s.fill.b, 0x30);
    CHECK_EQ(s.fill.a, 255);

    scheda::string out;
    CHECK(scheda::prop_get(&s, sample_props(), "fill", out));
    CHECK_STR(out, "#102030");

    // Unknown property must fail cleanly.
    CHECK(!scheda::prop_set(&s, sample_props(), "nope", "1"));
    return suite_summary("test_reflection");
}

int test_expression()
{
    scheda::string out;
    scheda::string error;

    CHECK(scheda::eval_expression("1 + 2 * 3", out, error));
    CHECK_STR(out, "7");

    CHECK(scheda::eval_expression("(1 + 2) * 3", out, error));
    CHECK_STR(out, "9");

    CHECK(scheda::eval_expression("10 / 4", out, error));
    CHECK_STR(out, "2.5");

    CHECK(scheda::eval_expression("if(5 > 3, \"big\", \"small\")", out, error));
    CHECK_STR(out, "big");

    CHECK(scheda::eval_expression("if(1, 42, 0)", out, error));
    CHECK_STR(out, "42");

    CHECK(scheda::eval_expression("\"a\" == \"a\"", out, error));
    CHECK_STR(out, "1");

    CHECK(scheda::eval_expression("-3 + 1", out, error));
    CHECK_STR(out, "-2");

    CHECK(scheda::eval_expression("!0 && 1", out, error));
    CHECK_STR(out, "1");

    CHECK(!scheda::eval_expression("1 +", out, error));
    CHECK(!error.empty());

    CHECK(!scheda::eval_expression("unknown(1)", out, error));
    return suite_summary("test_expression");
}

int test_color()
{
    scheda::color c;
    CHECK(scheda::color_from_string("#FF8000", c));
    CHECK_EQ(c.r, 255);
    CHECK_EQ(c.g, 128);
    CHECK_EQ(c.b, 0);
    CHECK_EQ(c.a, 255);

    CHECK(scheda::color_from_string("#01020304", c));
    CHECK_EQ(c.a, 4);

    CHECK(!scheda::color_from_string("#GGGGGG", c));
    CHECK(!scheda::color_from_string("#12345", c));
    CHECK_STR(scheda::color_to_string(scheda::color::rgb(1, 2, 3)),
              "#010203");
    return suite_summary("test_color");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_reflection();
    fails += test_expression();
    fails += test_color();
    printf("test_core: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
