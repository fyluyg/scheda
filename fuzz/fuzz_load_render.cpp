//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fuzz_load_render.cpp
/// \brief       libFuzzer target for the engine entry points: XML template
///              parsing, model-JSON parsing and (for inputs that parse) a
///              full render. Rendering fuzz inputs also exercises the
///              script step budget and loop guards on attacker-controlled
///              templates.
///
///              Consumed in two ways:
///              - libFuzzer:   clang -fsanitize=fuzzer,address, see
///                             SCHEDA_BUILD_FUZZERS in CMake;
///              - replay smoke: fuzz_driver.cpp feeds the seed corpus
///                             through the same entry on any compiler
///                             (no sanitizer coverage needed), registered
///                             as the `fuzz_smoke` ctest.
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
#include <scheda.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

/// Upper bound for a single fuzz input: keeps replay and rendering fast
/// while still allowing multi-kilobyte templates.
constexpr std::size_t k_max_input = 1u << 20;

/// NUL-terminate `data` into `buf` (the C ABI also accepts an explicit
/// length, but the model-JSON entry needs a C string anyway).
const char *cstr(const uint8_t *data, std::size_t size, char *buf)
{
    if (size >= k_max_input)
        size = k_max_input - 1;
    std::memcpy(buf, data, size);
    buf[size] = '\0';
    return buf;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
    if (size == 0)
        return 0;

    char *buf = static_cast<char *>(std::malloc(k_max_input));
    if (buf == nullptr)
        return 0;

    // Entry 1: XML template parsing, then a render for inputs that parse.
    // Each fuzz input gets a fresh report instance: no state carries
    // over, which keeps failures reproducible from the input alone.
    {
        sc_report_t report = sc_report_open();
        if (report != nullptr)
        {
            const char *xml = cstr(data, size, buf);
            if (sc_report_load_string(report, xml, std::strlen(xml)) ==
                SC_OK)
            {
                // Rendering a parsed template is the highest-value path:
                // layout, expressions, embedded data sources and the
                // script engine (step budget, loop guards) all run.
                (void)sc_report_render(report);
            }
            sc_report_close(report);
        }
    }

    // Entry 2: model-JSON parsing (designer / programmatic round-trip
    // format). A JSON document that parses is rendered too.
    {
        sc_report_t report = sc_report_open();
        if (report != nullptr)
        {
            const char *json = cstr(data, size, buf);
            if (sc_report_load_model_json(report, json, std::strlen(json)) ==
                SC_OK)
            {
                (void)sc_report_render(report);
            }
            sc_report_close(report);
        }
    }

    std::free(buf);
    return 0;
}
