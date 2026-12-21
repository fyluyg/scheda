//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        chart_render.hpp
/// \brief       Shared SVG chart renderer (used by the SVG and HTML backends).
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
#ifndef SCHEDA_BACKENDS_CHART_RENDER_HPP_
#define SCHEDA_BACKENDS_CHART_RENDER_HPP_

#include "layout/layout.hpp"

namespace scheda {

/// Emit a placed chart as SVG elements (bar / line / pie). The coordinates
/// use the chart box's absolute page position, matching the SVG/HTML canvas.
void render_chart_svg(const placed_chart &c, string &out);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_CHART_RENDER_HPP_ */
