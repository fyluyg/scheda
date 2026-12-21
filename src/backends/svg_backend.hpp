//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        svg_backend.hpp
/// \brief       SVG render backend for laid-out pages.
///
///              The lightest backend in the plan: no font embedding and no
///              pixel concerns, so it is ideal for eyeballing layout
///              correctness during early milestones.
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
#ifndef SCHEDA_BACKENDS_SVG_BACKEND_HPP_
#define SCHEDA_BACKENDS_SVG_BACKEND_HPP_

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// Render one laid-out page to an SVG document string.
string render_svg(const rendered_page &page);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_SVG_BACKEND_HPP_ */
