//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        dir_util.hpp
/// \brief       Directory helper shared by the demos, samples and tests.
///
///              ensure_dir creates a directory (and its parents) with
///              0755 permissions, tolerating an already-existing path.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from demos/viewer (recursive ensure_dir)
/// 2026-12-16 | 0.2.0 | fylu | Windows port: _mkdir (<direct.h>) instead of POSIX mkdir
/// 2026-12-18 | 0.2.1 | fylu | ensure_dir folded into common/plat/plat_util.hpp
//********************************************************************
#ifndef SCHEDA_DEMO_DIR_UTIL_HPP
#define SCHEDA_DEMO_DIR_UTIL_HPP

#include <string>

#include "plat/plat_util.hpp"

namespace scheda
{
namespace demo
{

/// Create `dir` and any missing parents (0755, best effort). An empty
/// path and an already-existing directory are both success.
inline bool ensure_dir(const std::string &dir)
{
    return scheda::plat::mkdir_p(dir);
}

} // namespace demo
} // namespace scheda

#endif // SCHEDA_DEMO_DIR_UTIL_HPP
