//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        sample_util.hpp
/// \brief       Shared helper for the runnable samples.
///
///              Resolves a resource (template / data file) copied next to
///              the sample executable, so a sample keeps working no matter
///              which directory it is started from.
///
/// \version     v0.3.2
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-15 | 0.2.0 | fylu | ensure_dir promoted from 16 samples; cjk_font forwarded to common/demo/cjk_font.hpp
/// 2026-12-16 | 0.3.0 | fylu | Windows port: exe_dir via GetModuleFileNameA (unistd.h is POSIX-only)
/// 2026-12-18 | 0.3.1 | fylu | exe_dir folded into common/plat/plat_util.hpp
/// 2026-12-18 | 0.3.2 | fylu | strip_suffix shared with the sample mains
//********************************************************************
#ifndef SCHEDA_SAMPLES_SAMPLE_UTIL_HPP_
#define SCHEDA_SAMPLES_SAMPLE_UTIL_HPP_

#include <string>

#include "demo/cjk_font.hpp"
#include "demo/dir_util.hpp"
#include "demo/template_data.hpp"
#include "plat/plat_util.hpp"

namespace sample_util {

/// Directory of the running executable (forwarded to the common
/// platform layer: /proc/self/exe on Linux, GetModuleFileNameA on
/// Windows, argv[0] directory as the last resort).
inline std::string exe_dir(const char *argv0)
{
    return scheda::plat::exe_dir(argv0);
}

/// Path of a resource copied next to the executable.
inline std::string resource(const char *argv0, const char *name)
{
    const std::string dir = exe_dir(argv0);
    return scheda::plat::join(dir, name);
}

/// Create the directory if it does not exist yet (0755, best effort).
inline bool ensure_dir(const char *dir)
{
    return scheda::demo::ensure_dir(dir != nullptr ? dir : "");
}

/// First installed CJK TrueType font, or "" when none is present. Samples
/// pass this to sc_report_set_cjk_font_path so the PDF backend stays host
/// agnostic instead of hard-coding a font location.
inline std::string cjk_font()
{
    return scheda::demo::find_cjk_font();
}

/// File name without its last extension ("orders.json" -> "orders",
/// "noext" -> "noext"). Data files are registered under this name.
/// Forwarded to the common implementation shared with the demos.
inline std::string strip_suffix(const std::string &name)
{
    return scheda::demo::basename_stem(name);
}

} // namespace sample_util

#endif /* SCHEDA_SAMPLES_SAMPLE_UTIL_HPP_ */
