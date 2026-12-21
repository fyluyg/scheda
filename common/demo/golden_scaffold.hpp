//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        golden_scaffold.hpp
/// \brief       Golden-sample rendering scaffold shared by the demos and
///              tests.
///
///              The golden template (samples/42_golden/42_golden.xml) is
///              the one report rendered by every backend: three data rows
///              and a "gimg" PNG data URI. This header holds the data
///              source, the image and the load+render wrapper so the
///              backend tests (tests/test_golden.cpp,
///              tests/test_cairo_backend.cpp) and the preview demos
///              (demos/gui/{gtk,fb,lvgl}) all drive the same input.
///
///              samples/42_golden/main.cpp keeps its own C ABI copy of
///              the image string (the sample is a pure C ABI consumer).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from tests + demos/gui (golden_rows / k_gimg / golden_render)
//********************************************************************
#ifndef SCHEDA_DEMO_GOLDEN_SCAFFOLD_HPP
#define SCHEDA_DEMO_GOLDEN_SCAFFOLD_HPP

#include <map>
#include <string>

#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

namespace scheda {
namespace demo {

/// 1x1 red PNG (8-bit RGB, stored deflate block) as a data URI. The
/// golden template embeds it three times (one per data row).
inline const char *const k_gimg =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAAD0lEQVR4AQEEAPv/"
    "AP8AAAMBAQCNHeWCAAAAAElFTkSuQmCC";

/// Three rows for the "golden" data source (Apple/Banana/Cherry).
struct golden_rows : scheda::row_source
{
    int idx = -1;
    bool next() override
    {
        if (idx < 2)
        {
            ++idx;
            return true;
        }
        return false;
    }
    scheda::string value(const scheda::string &column) const override
    {
        static const char *const items[] = {"Apple", "Banana", "Cherry"};
        static const char *const amounts[] = {"10", "20", "30"};
        if (idx < 0)
            return scheda::string();
        if (column == "item")
            return items[idx];
        if (column == "amount")
            return amounts[idx];
        return scheda::string();
    }
};

/// Load the golden template, feed the data source and the "gimg"
/// variable, render once.
inline bool golden_render(const std::string &template_path,
                          scheda::layout_result &result,
                          scheda::string &error)
{
    scheda::report_model model;
    if (!scheda::read_report_xml_file(template_path, model, error))
        return false;

    golden_rows rows;
    std::map<std::string, scheda::row_source *> sources;
    sources["golden"] = &rows;
    std::map<std::string, std::string> vars;
    vars["gimg"] = k_gimg;

    return scheda::layout_report_multi(model, sources, &vars, nullptr,
                                       result, error);
}

} // namespace demo
} // namespace scheda

#endif // SCHEDA_DEMO_GOLDEN_SCAFFOLD_HPP
