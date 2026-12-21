//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout_classify.cpp
/// \brief       Band role classification and band heights.
///
///              Split from layout.cpp (batch 3): `classify` maps the page's
///              band list onto the `band_set` role pointers used by the
///              main flow; `band_height` normalises a band's declared
///              height for section stacking.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "layout/layout_internal.hpp"

namespace scheda
{
namespace layout_detail
{

/// Fill band_set::paths for a band list (recursive: SubDetail nesting
/// uses the same model-path syntax as the JSON serialisation).
void fill_paths(const std::vector<std::unique_ptr<band>> &bands,
                const string &prefix, band_set &s)
{
    for (std::size_t i = 0; i < bands.size(); ++i)
    {
        const string path = prefix + ".bands[" + std::to_string(i) + "]";
        s.paths[bands[i].get()] = path;
        fill_paths(bands[i]->bands, path, s);
    }
}

band_set classify(const page &p)
{
    band_set s;
    fill_paths(p.bands, "page", s);
    for (std::size_t i = 0; i < p.bands.size(); ++i)
    {
        const auto &b = p.bands[i];
        switch (b->type)
        {
        case band_type::page_header:
            s.page_header = b.get();
            break;
        case band_type::page_footer:
            s.page_footer = b.get();
            break;
        case band_type::report_header:
            s.report_header = b.get();
            break;
        case band_type::report_footer:
            s.report_footer = b.get();
            break;
        case band_type::data_header:
            s.data_header = b.get();
            break;
        case band_type::data_footer:
            s.data_footer = b.get();
            break;
        case band_type::group_header:
            s.group_headers.push_back(b.get());
            break;
        case band_type::group_footer:
            s.group_footers.push_back(b.get());
            break;
        case band_type::data:
            s.data = b.get();
            break;
        case band_type::sub_detail_band:
            s.sub_detail = b.get();
            break;
        case band_type::sub_detail_header:
            s.sub_detail_header = b.get();
            break;
        case band_type::sub_detail_footer:
            s.sub_detail_footer = b.get();
            break;
        case band_type::tear_off_band:
            s.tear_off = b.get();
            break;
        default:
            break;
        }
    }
    return s;
}

double band_height(const band &b)
{
    return b.geometry.h > 0.0 ? b.geometry.h : 0.0;
}

} // namespace layout_detail
} // namespace scheda
