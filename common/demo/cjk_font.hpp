//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        cjk_font.hpp
/// \brief       CJK font discovery shared by the demos and tests.
///
///              Returns the first installed CJK font candidate (WSL and
///              Ubuntu images ship one of these) so renderers stay host
///              agnostic instead of hard-coding a font location.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from demos/gui (gtk/fb/lvgl) + samples/sample_util.hpp
//********************************************************************
#ifndef SCHEDA_DEMO_CJK_FONT_HPP
#define SCHEDA_DEMO_CJK_FONT_HPP

#include <fstream>
#include <string>

namespace scheda {
namespace demo {

/// First installed CJK font candidate, or "" when none is present.
inline std::string find_cjk_font()
{
    const char *const paths[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",   // Windows: MS YaHei
        "C:\\Windows\\Fonts\\simsun.ttc", // Windows: SimSun
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallback.ttf",
    };
    for (const char *p : paths)
    {
        std::ifstream in(p, std::ios::binary);
        if (in)
            return std::string(p);
    }
    return std::string();
}

} // namespace demo
} // namespace scheda

#endif // SCHEDA_DEMO_CJK_FONT_HPP
